import * as THREE from "three";
import { canvasTex, flatten } from "./util";

export type Spec = {
  id: string; name: string; desc: string; L: number; W: number; H: number; base: number; track: number; rf: number; rr: number; zf: number; zr: number;
  mass: number; accel: number; vmax: number; brake: number; grip: number; steer: number; pitch: number; colors: number[];
  eye: [number, number, number]; cabW: number; swR: number; analog: boolean; gears: number;
};

export const SPECS: Spec[] = [
  { id: "x6", name: "BMW X6", desc: "Купе-кроссовер, полный привод", L: 4.94, W: 2.0, H: 1.7, base: 2.97, track: 1.68, rf: 0.41, rr: 0.41, zf: 1.52, zr: -1.45, mass: 2200, accel: 8.2, vmax: 69, brake: 12, grip: 10.5, steer: 0.56, pitch: 1.0, colors: [0x101216, 0xe9eaec, 0x1c3f7a, 0x7a1018], eye: [0.42, 1.42, -0.12], cabW: 1.72, swR: 0.19, analog: false, gears: 8 },
  { id: "geely", name: "Geely Monjaro", desc: "Большой кроссовер", L: 4.77, W: 1.9, H: 1.69, base: 2.85, track: 1.6, rf: 0.39, rr: 0.39, zf: 1.45, zr: -1.4, mass: 1900, accel: 6.4, vmax: 60, brake: 11, grip: 9.8, steer: 0.55, pitch: 1.08, colors: [0x1f4a44, 0x8d939b, 0xf1f1f1, 0x16181c], eye: [0.4, 1.42, -0.1], cabW: 1.66, swR: 0.185, analog: false, gears: 8 },
  { id: "lada", name: "Lada Vesta", desc: "Народный седан", L: 4.41, W: 1.76, H: 1.5, base: 2.64, track: 1.5, rf: 0.33, rr: 0.33, zf: 1.35, zr: -1.29, mass: 1250, accel: 4.6, vmax: 50, brake: 10, grip: 9, steer: 0.58, pitch: 1.2, colors: [0xb31b1b, 0xc4c8ce, 0x2a4f8c, 0xf2f2f2], eye: [0.37, 1.23, -0.15], cabW: 1.52, swR: 0.185, analog: true, gears: 5 },
  { id: "mtz", name: "Трактор МТЗ-82", desc: "«Беларус»: не спеша, но везде", L: 3.93, W: 1.97, H: 2.8, base: 2.37, track: 1.6, rf: 0.5, rr: 0.86, zf: 1.35, zr: -1.02, mass: 3900, accel: 2.4, vmax: 10.5, brake: 7, grip: 12, steer: 0.72, pitch: 0.55, colors: [0x1f62b5, 0xc0261c, 0x2c7a3c], eye: [0.02, 2.3, -0.9], cabW: 1.4, swR: 0.23, analog: true, gears: 4 },
  { id: "belaz", name: "БелАЗ-7555", desc: "Карьерный самосвал, 55 тонн", L: 8.9, W: 5.0, H: 4.7, base: 4.1, track: 3.8, rf: 1.3, rr: 1.3, zf: 2.6, zr: -1.7, mass: 40000, accel: 2.6, vmax: 16.6, brake: 6, grip: 11, steer: 0.55, pitch: 0.42, colors: [0xf2b707, 0xe05a12, 0xe8e8e8], eye: [1.6, 4.15, 2.75], cabW: 1.6, swR: 0.25, analog: true, gears: 6 },
  { id: "bus", name: "Автобус ЛиАЗ-5292", desc: "Городской маршрут", L: 11.99, W: 2.55, H: 3.15, base: 5.96, track: 2.1, rf: 0.5, rr: 0.5, zf: 3.35, zr: -2.6, mass: 11000, accel: 2.2, vmax: 22, brake: 6.5, grip: 9, steer: 0.68, pitch: 0.6, colors: [0xf08a10, 0x2c8a4a, 0xe9ecef, 0x1f62b5], eye: [0.72, 2.25, 5.0], cabW: 2.4, swR: 0.26, analog: true, gears: 5 },
];

const std = (color: number, metalness = 0.1, roughness = 0.7, extra: THREE.MeshStandardMaterialParameters = {}) => new THREE.MeshStandardMaterial({ color, metalness, roughness, ...extra });
const M = {
  black: std(0x0d0e10, 0.1, 0.6), rubber: std(0x151516, 0, 0.95), chrome: std(0xd8dde3, 1, 0.18), rim: std(0xaeb4bc, 0.9, 0.3), darkrim: std(0x3a3d42, 0.9, 0.35),
  glass: std(0x1a2a38, 0.9, 0.08, { transparent: true, opacity: 0.55, depthWrite: false }), head: std(0xffffff, 0.2, 0.1, { emissive: 0x777766 }),
  amber: std(0xff9a20, 0.2, 0.3, { emissive: 0x552a00 }), white: std(0xeef0f2, 0.05, 0.6), grey: std(0x6c7078, 0.3, 0.6),
};

function mesh(g: THREE.Object3D, geo: THREE.BufferGeometry, mat: THREE.Material, x = 0, y = 0, z = 0, rx = 0, ry = 0, rz = 0) {
  const m = new THREE.Mesh(geo, mat);
  m.position.set(x, y, z);
  m.rotation.set(rx, ry, rz);
  m.castShadow = true;
  g.add(m);
  return m;
}
const box = (g: THREE.Object3D, mat: THREE.Material, w: number, h: number, d: number, x: number, y: number, z: number, rx = 0, ry = 0, rz = 0) =>
  mesh(g, new THREE.BoxGeometry(w, h, d), mat, x, y, z, rx, ry, rz);
const cyl = (g: THREE.Object3D, mat: THREE.Material, r1: number, r2: number, h: number, x: number, y: number, z: number, rx = 0, ry = 0, rz = 0, seg = 16) =>
  mesh(g, new THREE.CylinderGeometry(r1, r2, h, seg), mat, x, y, z, rx, ry, rz);
function strut(g: THREE.Object3D, mat: THREE.Material, a: THREE.Vector3, b: THREE.Vector3, w: number, d = w) {
  const m = box(g, mat, w, a.distanceTo(b), d, (a.x + b.x) / 2, (a.y + b.y) / 2, (a.z + b.z) / 2);
  m.quaternion.setFromUnitVectors(new THREE.Vector3(0, 1, 0), b.clone().sub(a).normalize());
  return m;
}
const V = (x: number, y: number, z: number) => new THREE.Vector3(x, y, z);

/** Выдавливает боковой профиль [z, y] на ширину w со скруглением кромок. */
function extrude(g: THREE.Object3D, mat: THREE.Material, shape: THREE.Shape, w: number, bevel = 0.08, x = 0) {
  const geo = new THREE.ExtrudeGeometry(shape, { depth: w - bevel * 2, bevelEnabled: bevel > 0, bevelThickness: bevel, bevelSize: bevel, bevelOffset: -bevel, bevelSegments: 3, curveSegments: 14 });
  geo.translate(0, 0, -(w - bevel * 2) / 2);
  geo.rotateY(-Math.PI / 2);
  return mesh(g, geo, mat, x);
}
const poly = (pts: number[][]) => {
  const s = new THREE.Shape();
  pts.forEach((p, i) => (i ? s.lineTo(p[0], p[1]) : s.moveTo(p[0], p[1])));
  return s;
};

export function makeWheel(r: number, width: number, rimMat: THREE.Material = M.rim, lugs = false) {
  const g = new THREE.Group();
  const tyre = new THREE.LatheGeometry([[r * 0.62, -width / 2], [r * 0.93, -width / 2], [r, -width * 0.32], [r, width * 0.32], [r * 0.93, width / 2], [r * 0.62, width / 2]].map((p) => new THREE.Vector2(p[0], p[1])), 24);
  mesh(g, tyre, M.rubber, 0, 0, 0, 0, 0, Math.PI / 2);
  if (lugs) for (let i = 0; i < 18; i++) { const a = (i / 18) * Math.PI * 2; box(g, M.rubber, width * 0.95, r * 0.11, r * 0.13, 0, Math.cos(a) * r, Math.sin(a) * r, a, 0.35); }
  cyl(g, M.black, r * 0.62, r * 0.62, width * 0.7, 0, 0, 0, 0, 0, Math.PI / 2);
  for (const s of [-1, 1]) {
    mesh(g, new THREE.TorusGeometry(r * 0.6, r * 0.04, 6, 24), rimMat, s * width * 0.46, 0, 0, 0, Math.PI / 2);
    cyl(g, rimMat, r * 0.17, r * 0.17, 0.05, s * width * 0.45, 0, 0, 0, 0, Math.PI / 2, 10);
    for (let i = 0; i < 5; i++) {
      const a = (i / 5) * Math.PI * 2;
      box(g, rimMat, 0.035, r * 0.5, r * 0.12, s * width * 0.43, Math.cos(a) * r * 0.36, Math.sin(a) * r * 0.36, a);
    }
  }
  return flatten(g);
}

export function samoyed() {
  const g = new THREE.Group();
  const fur = std(0xf6f4ee, 0, 1), dark = std(0x151210, 0.2, 0.4), pink = std(0xe8788a, 0, 0.6);
  const blob = (r: number, x: number, y: number, z: number, sx = 1, sy = 1, sz = 1, mat: THREE.Material = fur) => {
    const geo = new THREE.IcosahedronGeometry(r, mat === fur ? 3 : 2);
    if (mat === fur) {
      const p = geo.attributes.position;
      for (let i = 0; i < p.count; i++) {
        const k = 1 + Math.sin(p.getX(i) * 190) * Math.sin(p.getY(i) * 170) * Math.sin(p.getZ(i) * 210) * 0.09;
        p.setXYZ(i, p.getX(i) * k, p.getY(i) * k, p.getZ(i) * k);
      }
    }
    mesh(g, geo, mat, x, y, z).scale.set(sx, sy, sz);
  };
  blob(0.17, 0, 0.18, -0.06, 1.05, 1, 1.15);
  blob(0.14, 0, 0.3, 0.03, 1, 1.25, 0.95);
  for (const s of [-1, 1]) {
    blob(0.05, s * 0.08, 0.14, 0.14, 1, 2.4, 1);
    blob(0.055, s * 0.09, 0.03, 0.18, 1, 0.7, 1.3);
  }
  const head = new THREE.Group();
  const n0 = g.children.length;
  blob(0.12, 0, 0.53, 0.07, 1.1, 0.98, 1);
  blob(0.06, 0, 0.5, 0.18, 0.95, 0.8, 1.3);
  blob(0.022, 0, 0.515, 0.26, 1.2, 0.9, 1, dark);
  blob(0.025, 0, 0.455, 0.225, 1, 0.3, 1.3, pink);
  for (const s of [-1, 1]) {
    blob(0.015, s * 0.048, 0.565, 0.175, 1, 1, 1, dark);
    mesh(g, new THREE.ConeGeometry(0.047, 0.11, 8), fur, s * 0.085, 0.66, 0.045, 0, 0, -s * 0.28);
    mesh(g, new THREE.ConeGeometry(0.025, 0.065, 6), pink, s * 0.083, 0.652, 0.072, 0, 0, -s * 0.28);
  }
  g.children.slice(n0).forEach((c) => head.add(c));
  head.userData.keep = true;
  g.add(head);
  mesh(g, new THREE.TorusGeometry(0.09, 0.045, 8, 14, Math.PI * 1.4), fur, 0, 0.29, -0.23, 0, Math.PI / 2, 0);
  flatten(g);
  g.userData.head = head;
  return g;
}

function plate(g: THREE.Object3D, y: number, z: number, back: boolean) {
  const t = canvasTex(256, 56, (c) => {
    c.fillStyle = "#f4f4f4"; c.fillRect(0, 0, 256, 56); c.strokeStyle = "#111"; c.lineWidth = 4; c.strokeRect(2, 2, 252, 52); c.fillStyle = "#111";
    c.font = "bold 36px monospace"; c.fillText("Е 196 КБ", 10, 40); c.font = "bold 26px monospace"; c.fillText("96", 208, 30); c.font = "11px sans-serif"; c.fillText("RUS", 212, 45);
    c.fillRect(198, 4, 3, 48);
  });
  const m = mesh(g, new THREE.PlaneGeometry(0.52, 0.114), new THREE.MeshBasicMaterial({ map: t, color: 0xcccccc }), 0, y, z, 0, back ? Math.PI : 0, 0);
  m.castShadow = false;
}

export type Vehicle = {
  group: THREE.Group; wheels: { pivot: THREE.Group; spin: THREE.Group; front: boolean; r: number }[]; door: THREE.Group; tail: THREE.MeshStandardMaterial;
  headPos: [number, number, number]; paint: THREE.MeshStandardMaterial;
};

export function buildVehicle(spec: Spec, color: number, detailed = true): Vehicle {
  const g = new THREE.Group();
  const paint = std(color, 0.55, 0.28, { envMapIntensity: 1.3 });
  const tail = std(0xb50d0d, 0.2, 0.25, { emissive: 0x440000 });
  const door = new THREE.Group();
  door.userData.keep = true;
  const { L, W, zf, zr, rf, rr, id } = spec;
  const hw = W / 2;
  let headPos: [number, number, number] = [0.62, 0.8, L / 2];
  const car = id === "x6" || id === "geely" || id === "lada";

  if (car) {
    const belt = id === "lada" ? 0.95 : 1.1, sill = id === "lada" ? 0.3 : 0.36, H = spec.H, ra = rf + 0.07;
    const f = L / 2, b = -L / 2;
    const s = new THREE.Shape();
    s.moveTo(b + 0.05, sill + 0.15);
    s.lineTo(zr - ra, sill);
    s.absarc(zr, rf, ra, Math.PI, 0, true);
    s.lineTo(zf - ra, sill);
    s.absarc(zf, rf, ra, Math.PI, 0, true);
    s.lineTo(f - 0.14, sill);
    s.quadraticCurveTo(f, sill + 0.05, f, sill + 0.28);
    s.lineTo(f - 0.03, belt - 0.24);
    s.quadraticCurveTo(f - 0.1, belt - 0.09, f - 0.45, belt - 0.07);
    const cowl = id === "x6" ? 0.92 : id === "geely" ? 1.0 : 0.95;
    s.quadraticCurveTo(cowl + 0.4, belt + 0.02, cowl, belt);
    s.lineTo(b + (id === "lada" ? 0.3 : 0.2), belt + (id === "x6" ? 0.08 : 0.02));
    s.quadraticCurveTo(b - 0.02, belt, b, belt - 0.2);
    s.closePath();
    extrude(g, paint, s, W, 0.14);
    // остекление и крыша
    const rf0 = cowl - (id === "lada" ? 0.72 : 0.68), rb = id === "x6" ? -0.55 : id === "geely" ? -1.55 : -0.8;
    const tl = id === "x6" ? b + 0.38 : id === "geely" ? b + 0.14 : b + 0.85;
    const roof = H - 0.05;
    const glass = poly([[cowl - 0.02, belt], [rf0, roof], [rb, roof - (id === "x6" ? 0.02 : 0)], [tl, belt + 0.04]]);
    extrude(g, M.glass, glass, W - 0.3, 0.1);
    const rs = new THREE.Shape();
    rs.moveTo(rf0 + 0.08, roof - 0.04);
    rs.quadraticCurveTo((rf0 + rb) / 2, H + 0.07, rb - 0.05, roof - 0.02);
    rs.lineTo(rb, roof - 0.09);
    rs.lineTo(rf0, roof - 0.09);
    extrude(g, paint, rs, W - 0.34, 0.05);
    for (const k of [-1, 1]) {
      const x = k * (hw - 0.17);
      strut(g, paint, V(x, belt - 0.02, cowl - 0.02), V(x, roof - 0.04, rf0), 0.07);
      strut(g, M.black, V(k * (hw - 0.15), belt, -0.18), V(x, roof - 0.04, -0.22), 0.05, 0.11);
      strut(g, paint, V(x, roof - 0.04, rb), V(x, belt, tl + 0.06), 0.09, id === "geely" ? 0.1 : 0.2);
      strut(g, M.chrome, V(k * (hw - 0.13), belt + 0.02, cowl - 0.1), V(k * (hw - 0.13), belt + 0.05, tl + 0.15), 0.02);
      // зеркала, ручки, молдинги, арки
      box(g, paint, 0.24, 0.13, 0.17, k * (hw + 0.1), belt + 0.1, cowl - 0.2);
      box(g, M.black, 0.02, 0.1, 0.14, k * (hw + 0.1), belt + 0.1, cowl - 0.29);
      for (const z of [0.25, -0.7]) box(g, M.chrome, 0.015, 0.03, 0.17, k * (hw + 0.005), belt - 0.14, z);
      box(g, M.black, 0.02, belt - sill - 0.06, 0.012, k * (hw + 0.002), (belt + sill) / 2, 0.62);
      box(g, M.black, 0.04, 0.14, zf - zr - ra * 2 - 0.05, k * (hw - 0.01), sill + 0.05, (zf + zr) / 2);
      if (id !== "lada") for (const z of [zf, zr]) mesh(g, new THREE.TorusGeometry(ra + 0.015, 0.035, 6, 20, Math.PI), M.black, k * (hw - 0.02), rf, z, 0, Math.PI / 2, 0);
    }
    if (id === "x6") {
      for (const k of [-1, 1]) {
        box(g, M.chrome, 0.31, 0.25, 0.04, k * 0.175, 0.74, f - 0.015);
        box(g, M.black, 0.27, 0.21, 0.05, k * 0.175, 0.74, f - 0.005);
        for (let i = -2; i <= 2; i++) box(g, M.grey, 0.012, 0.19, 0.055, k * 0.175 + i * 0.05, 0.74, f - 0.004);
        box(g, M.head, 0.4, 0.085, 0.09, k * 0.66, 0.84, f - 0.08, 0, k * 0.18);
        box(g, M.black, 0.42, 0.22, 0.05, k * 0.64, 0.5, f - 0.02);
        box(g, tail, 0.52, 0.075, 0.06, k * 0.65, belt - 0.11, b + 0.005, 0, -k * 0.1);
        cyl(g, M.chrome, 0.07, 0.07, 0.12, k * 0.55, 0.45, b + 0.03, Math.PI / 2);
      }
      box(g, M.black, W - 0.55, 0.06, 0.2, 0, belt + 0.14, b + 0.22);
      headPos = [0.66, 0.84, f];
    } else if (id === "geely") {
      box(g, M.black, 1.05, 0.38, 0.05, 0, 0.71, f - 0.005);
      for (let i = -7; i <= 7; i++) box(g, M.chrome, 0.016, 0.34, 0.06, i * 0.068, 0.71, f - 0.002);
      for (const k of [-1, 1]) {
        box(g, M.head, 0.33, 0.07, 0.09, k * 0.7, 0.92, f - 0.09, 0, k * 0.2);
        box(g, M.head, 0.1, 0.2, 0.05, k * 0.76, 0.62, f - 0.02);
        box(g, M.chrome, 0.2, 0.08, 0.1, k * 0.5, 0.42, b + 0.03);
      }
      box(g, tail, W - 0.3, 0.06, 0.06, 0, belt - 0.08, b + 0.005);
      for (const k of [-1, 1]) box(g, M.chrome, 0.04, 0.04, 1.8, k * 0.66, H + 0.09, -0.45);
      headPos = [0.7, 0.92, f];
    } else {
      box(g, M.black, 0.8, 0.22, 0.05, 0, 0.62, f - 0.005);
      for (const k of [-1, 1]) {
        box(g, M.chrome, 0.62, 0.035, 0.05, k * 0.27, 0.6, f + 0.012, 0, 0, k * 0.34);
        strut(g, M.chrome, V(k * (hw - 0.01), 0.82, 0.55), V(k * (hw - 0.01), 0.45, -0.75), 0.015);
        box(g, M.head, 0.36, 0.11, 0.09, k * 0.6, 0.73, f - 0.07, 0, k * 0.22);
        box(g, tail, 0.3, 0.16, 0.06, k * 0.66, belt - 0.14, b + 0.005);
      }
      mesh(g, new THREE.TorusGeometry(0.07, 0.013, 6, 18), M.chrome, 0, 0.66, f + 0.03);
      cyl(g, M.black, 0.004, 0.006, 0.4, 0, H + 0.2, -0.75, -0.7);
      headPos = [0.6, 0.73, f];
    }
    plate(g, 0.47, f + 0.02, false);
    plate(g, belt - 0.2, b - 0.012, true);
    // задняя правая дверь (открывается при посадке пассажира)
    door.position.set(-hw - 0.006, 0, -0.22);
    box(door, paint, 0.03, belt - sill - 0.08, 0.82, -0.005, (belt + sill) / 2 + 0.02, -0.43);
    box(door, M.glass, 0.02, 0.38, 0.66, 0.1, belt + 0.21, -0.4, 0, 0, -0.17);
    box(door, M.chrome, 0.02, 0.03, 0.17, -0.025, belt - 0.14, -0.66);
    // водитель
    cyl(g, M.grey, 0.17, 0.2, 0.55, spec.eye[0], belt - 0.02, spec.eye[2] - 0.18);
    mesh(g, new THREE.SphereGeometry(0.12, 12, 10), std(0xd9a184), spec.eye[0], belt + 0.37, spec.eye[2] - 0.16);
  } else if (id === "mtz") {
    const engine = poly([[-0.1, 0.75], [1.9, 0.75], [1.93, 1.55], [1.75, 1.66], [-0.1, 1.75]]);
    extrude(g, paint, engine, 0.72, 0.08);
    box(g, M.black, 0.6, 0.55, 0.05, 0, 1.2, 1.94);
    for (let i = 0; i < 6; i++) box(g, M.grey, 0.56, 0.025, 0.06, 0, 0.98 + i * 0.09, 1.95);
    box(g, M.grey, 0.55, 0.45, 3, 0, 0.72, 0.15);
    box(g, M.black, 0.5, 0.25, 0.5, 0, 0.8, 2.0);
    cyl(g, M.black, 0.06, 0.06, 1.3, -0.24, 2.2, 0.75);
    cyl(g, M.black, 0.1, 0.1, 0.4, -0.24, 2.0, 0.75);
    box(g, paint, 1.5, 0.1, 1.5, 0, 1.32, -0.85);
    for (const x of [-0.72, 0.72]) for (const z of [-1.55, -0.12]) strut(g, paint, V(x, 1.35, z), V(x * 0.93, 2.72, z * 0.93 - 0.06), 0.07);
    box(g, M.glass, 1.42, 1.3, 1.42, 0, 2.02, -0.84);
    box(g, M.white, 1.56, 0.13, 1.66, 0, 2.76, -0.84);
    cyl(g, M.amber, 0.08, 0.08, 0.12, 0.4, 2.89, -0.6);
    for (const k of [-1, 1]) {
      mesh(g, new THREE.TorusGeometry(rr + 0.1, 0.06, 6, 16, Math.PI * 0.75), paint, k * 0.9, rr, zr, 0, Math.PI / 2, 0).scale.set(1, 1, 3);
      box(g, M.head, 0.16, 0.16, 0.08, k * 0.45, 1.9, -0.05);
      box(g, tail, 0.14, 0.14, 0.06, k * 0.8, 1.55, -1.82);
      box(g, M.black, 0.08, 0.3, 0.16, k * 0.95, 2.15, -0.12);
    }
    box(g, M.black, 0.1, 0.1, 0.7, 0, 0.6, -1.9);
    cyl(g, M.grey, 0.22, 0.22, 0.55, 0, 1.75, -1.05);
    mesh(g, new THREE.SphereGeometry(0.13, 12, 10), std(0xd9a184), 0, 2.18, -1.02);
    door.position.set(-0.72, 0, -0.2);
    box(door, paint, 0.04, 0.6, 1.0, 0, 1.65, -0.55);
    box(door, M.glass, 0.02, 0.7, 1.0, 0, 2.3, -0.55);
    plate(g, 1.45, -1.86, true);
    headPos = [0.45, 1.9, 0.1];
  } else if (id === "belaz") {
    box(g, M.grey, 1.6, 0.9, 7.6, 0, 1.65, 0);
    box(g, paint, 1.7, 1.5, 1.2, 0, 2.2, 3.55);
    box(g, M.black, 1.45, 1.2, 0.08, 0, 2.2, 4.18);
    for (let i = 0; i < 9; i++) box(g, M.chrome, 1.4, 0.035, 0.09, 0, 1.7 + i * 0.125, 4.2);
    box(g, paint, 5.0, 0.55, 0.45, 0, 1.25, 4.25);
    box(g, paint, 4.9, 0.18, 2.3, 0, 3.0, 3.2);
    for (let x = -2.4; x <= 2.45; x += 0.8) cyl(g, M.white, 0.035, 0.035, 1.0, x, 3.55, 4.3);
    box(g, M.white, 3.0, 0.07, 0.07, -0.9, 4.05, 4.3);
    // кабина слева
    box(g, paint, 1.7, 0.55, 1.6, 1.55, 3.35, 2.85);
    box(g, M.glass, 1.6, 0.95, 1.5, 1.55, 4.1, 2.85);
    for (const x of [0.76, 2.34]) for (const z of [2.12, 3.58]) strut(g, paint, V(x, 3.6, z), V(x, 4.6, z), 0.1);
    box(g, paint, 1.85, 0.16, 1.85, 1.55, 4.66, 2.85);
    cyl(g, M.amber, 0.12, 0.12, 0.16, 1.55, 4.83, 2.85);
    for (let i = 0; i < 7; i++) box(g, M.chrome, 0.7, 0.05, 0.14, -0.3, 0.7 + i * 0.36, 4.52 - i * 0.07);
    // кузов-самосвал
    const bed = poly([[-4.45, 3.3], [-3.2, 2.45], [1.7, 2.2], [1.85, 4.55], [3.1, 4.7], [3.1, 4.85], [1.65, 4.75], [1.55, 3.9]]);
    for (const k of [-1, 1]) extrude(g, paint, poly([[-4.45, 3.3], [-3.2, 2.45], [1.7, 2.2], [1.9, 4.55], [-4.4, 4.2]]), 0.22, 0.05, k * 2.45);
    extrude(g, paint, poly([[-4.45, 3.2], [-3.2, 2.35], [1.7, 2.1], [1.7, 2.35], [-3.2, 2.6], [-4.45, 3.45]]), 4.9, 0.04);
    box(g, paint, 4.9, 2.4, 0.25, 0, 3.4, 1.75);
    extrude(g, paint, bed, 0.3, 0.05, -1.2);
    box(g, paint, 4.6, 0.16, 1.7, 0, 4.78, 2.4);
    for (let i = 0; i < 6; i++) for (const k of [-1, 1]) box(g, M.grey, 0.05, 1.7, 0.16, k * 2.57, 3.3, -3 + i * 0.85);
    for (const k of [-1, 1]) {
      cyl(g, M.chrome, 0.14, 0.14, 1.6, k * 0.95, 1.9, -0.2, -0.6);
      box(g, M.head, 0.38, 0.26, 0.1, k * 1.9, 1.28, 4.5);
      box(g, tail, 0.3, 0.3, 0.1, k * 1.5, 1.9, -3.85);
      box(g, M.rubber, 1.1, 1.4, 0.08, k * 1.85, 1.3, -3.4);
    }
    door.position.set(-0.8, 0, 1);
    plate(g, 1.25, 4.5, false);
    headPos = [1.9, 1.3, 4.5];
  } else {
    // автобус
    const body = new THREE.Shape();
    const f = L / 2, b = -L / 2;
    body.moveTo(b, 0.45);
    body.lineTo(zr - 0.62, 0.36); body.absarc(zr, 0.5, 0.62, Math.PI, 0, true);
    body.lineTo(zf - 0.62, 0.36); body.absarc(zf, 0.5, 0.62, Math.PI, 0, true);
    body.lineTo(f - 0.1, 0.36); body.quadraticCurveTo(f, 0.4, f, 0.7); body.lineTo(f, 1.25); body.lineTo(b, 1.3);
    extrude(g, paint, body, W, 0.12);
    const top = poly([[b, 2.55], [f - 0.12, 2.55], [f - 0.22, 3.05], [b + 0.05, 3.05]]);
    extrude(g, M.white, top, W, 0.16);
    box(g, M.grey, 1.8, 0.24, 4.5, 0, 3.16, -1.5);
    box(g, M.glass, W - 0.04, 1.36, L - 0.1, 0, 1.9, -0.02);
    for (let z = b + 0.04; z < f - 0.5; z += 1.48) for (const k of [-1, 1]) box(g, M.black, 0.06, 1.3, 0.09, k * (hw - 0.01), 1.92, z);
    for (const k of [-1, 1]) {
      strut(g, M.black, V(k * (hw - 0.05), 1.25, f - 0.03), V(k * (hw - 0.05), 2.6, f - 0.1), 0.09);
      box(g, M.head, 0.34, 0.18, 0.05, k * 0.9, 0.82, f - 0.01);
      box(g, tail, 0.18, 0.5, 0.05, k * 1.05, 1.1, b - 0.01);
      strut(g, M.black, V(k * hw, 2.75, f - 0.15), V(k * (hw + 0.32), 2.45, f + 0.25), 0.05);
      box(g, M.black, 0.12, 0.42, 0.2, k * (hw + 0.34), 2.25, f + 0.25);
    }
    box(g, M.white, W + 0.01, 0.1, L - 0.6, 0, 1.12, -0.1);
    for (const z of [4.75, -0.1]) for (const d of [-0.36, 0.36]) {
      box(g, M.black, 0.04, 2.2, 0.68, -hw - 0.012, 1.48, z + d);
      box(g, M.glass, 0.05, 1.8, 0.56, -hw - 0.02, 1.6, z + d);
    }
    const route = canvasTex(512, 80, (c) => { c.fillStyle = "#08090a"; c.fillRect(0, 0, 512, 80); c.fillStyle = "#ffb020"; c.font = "bold 46px sans-serif"; c.textAlign = "center"; c.fillText("21  ЖБИ — Академический", 256, 56, 500); });
    mesh(g, new THREE.PlaneGeometry(1.9, 0.3), new THREE.MeshBasicMaterial({ map: route }), 0, 2.76, f - 0.1, -0.2);
    door.position.set(-hw - 0.04, 0, -1);
    plate(g, 0.62, f + 0.012, false);
    plate(g, 0.7, b - 0.012, true);
    headPos = [0.9, 0.82, f];
  }
  g.add(door);
  flatten(g);
  if (detailed) flatten(door);

  const wheels: Vehicle["wheels"] = [];
  for (const front of [true, false])
    for (const k of [-1, 1]) {
      const r = front ? rf : rr, z = front ? zf : zr;
      const width = id === "belaz" ? (front ? 0.9 : 1.5) : id === "mtz" ? (front ? 0.26 : 0.46) : id === "bus" ? (front ? 0.32 : 0.55) : W * 0.14;
      const pivot = new THREE.Group(), spin = makeWheel(r, width, id === "x6" ? M.darkrim : id === "mtz" ? std(0xd8d0b0) : id === "belaz" ? paint : M.rim, id === "mtz" || id === "belaz");
      const x = id === "belaz" && !front ? k * 1.7 : k * (id === "mtz" ? (front ? 0.72 : 0.92) : spec.track / 2);
      pivot.position.set(x, r, z);
      pivot.add(spin);
      pivot.userData.keep = true;
      g.add(pivot);
      wheels.push({ pivot, spin, front, r });
    }
  return { group: g, wheels, door, tail, headPos, paint };
}

// ====================== салоны ======================
export type Dash = { speed: number; rpm: number; gear: string; steer: number; t: number };

const LOOK: Record<string, { dash: number; trim: number; seat: number; accent: number; brand: string }> = {
  x6: { dash: 0x17181b, trim: 0x8a8f96, seat: 0x5a2a1e, accent: 0x2a7fff, brand: "BMW" },
  geely: { dash: 0x222325, trim: 0xc0a070, seat: 0xc8b598, accent: 0x38d0c0, brand: "GEELY" },
  lada: { dash: 0x35373b, trim: 0x8c9096, seat: 0x3b3f48, accent: 0xff8a20, brand: "LADA" },
  mtz: { dash: 0x2a2c2a, trim: 0x1f62b5, seat: 0x222222, accent: 0xffd040, brand: "МТЗ" },
  belaz: { dash: 0x4a4e52, trim: 0xf2b707, seat: 0x1d2733, accent: 0xffc020, brand: "БЕЛАЗ" },
  bus: { dash: 0x3a3e44, trim: 0xf08a10, seat: 0x243a70, accent: 0x40e070, brand: "ЛиАЗ" },
};

export function buildInterior(spec: Spec, color: number, nav: HTMLCanvasElement) {
  const g = new THREE.Group();
  const look = LOOK[spec.id];
  const [ex, ey, ez] = spec.eye;
  const plastic = std(look.dash, 0.1, 0.75), soft = std(look.dash + 0x0a0a0a, 0, 0.95), trim = std(look.trim, 0.7, 0.35), seat = std(look.seat, 0.05, 0.8),
    paint = std(color, 0.5, 0.3), accent = new THREE.MeshBasicMaterial({ color: look.accent }), skin = std(0xd29c7c, 0, 0.75), sleeve = std(0x27313f, 0, 0.95), ceil = std(spec.id === "geely" ? 0xb8ae9c : 0x3c3e42, 0, 1);
  const big = spec.id === "bus" || spec.id === "belaz" || spec.id === "mtz";
  const cx = spec.id === "bus" ? 0 : spec.id === "belaz" ? ex : 0, hw = spec.cabW / 2;
  const dy = ey - (big ? 0.58 : 0.4); // верх панели
  const dz = ez + (spec.id === "mtz" ? 0.62 : 0.64);

  // пол, панель приборов
  box(g, soft, spec.cabW, 0.06, 2.4, cx, ey - (big ? 1.55 : 1.12), ez - 0.1);
  if (spec.id === "mtz") {
    box(g, plastic, 0.62, 0.32, 0.3, ex, dy - 0.17, dz + 0.12);
    box(g, paint, 0.7, 0.3, 1.9, 0, dy - 0.45, dz + 1.3);
    box(g, paint, 0.6, 0.02, 1.9, 0, dy - 0.29, dz + 1.3);
    cyl(g, std(0x111111), 0.06, 0.06, 1.2, -0.24, ey + 0.1, ez + 1.6);
  } else {
    const prof = poly([[dz - 0.02, dy - 0.3], [dz + 0.02, dy - 0.03], [dz + 0.14, dy], [dz + 0.52, dy - 0.04], [dz + 0.52, dy - 0.45], [dz + 0.12, dy - 0.5]]);
    extrude(g, plastic, prof, spec.cabW, 0.03, cx);
    box(g, trim, spec.cabW - 0.08, 0.018, 0.01, cx, dy - 0.11, dz - 0.015);
    box(g, accent, spec.cabW - 0.12, 0.005, 0.008, cx, dy - 0.135, dz - 0.016);
    // дефлекторы
    for (const x of [ex + 0.33, ex - 0.33, cx - hw + 0.16]) {
      box(g, M.black, 0.15, 0.07, 0.02, x, dy - 0.07, dz - 0.012);
      for (let i = -1; i <= 1; i++) box(g, trim, 0.14, 0.005, 0.01, x, dy - 0.07 + i * 0.022, dz - 0.026);
    }
  }
  // стойки, крыша, двери
  const top = ey + (big ? 0.55 : 0.3);
  const az = dz + (spec.id === "mtz" ? 0.1 : 0.5), tz = ez + (big ? 0.45 : 0.28);
  for (const k of [-1, 1]) {
    const x = cx + k * hw;
    strut(g, plastic, V(x, dy - 0.05, az), V(x - k * 0.1, top, tz), big ? 0.08 : 0.07, 0.05);
    strut(g, plastic, V(x - k * 0.04, ey - 0.45, ez - 0.55), V(x - k * 0.1, top, ez - 0.5), 0.09, 0.14);
    strut(g, plastic, V(x - k * 0.1, top, tz), V(x - k * 0.1, top, ez - 1.6), 0.08, 0.08);
    box(g, soft, 0.07, big ? 0.25 : 0.62, az - ez + 1.3, x + k * 0.03, ey - (big ? 0.8 : 0.69), (az + ez - 1.3) / 2);
    box(g, trim, 0.02, 0.03, 0.9, x - k * 0.012, ey - (big ? 0.68 : 0.45), ez + 0.05);
    if (!big) {
      box(g, plastic, 0.12, 0.05, 0.5, x - k * 0.06, ey - 0.6, ez + 0.05);
      // боковые зеркала
      box(g, paint, 0.22, 0.13, 0.09, x + k * 0.17, ey - 0.27, az - 0.18);
      box(g, std(0x8fa6bd, 1, 0.08), 0.18, 0.095, 0.01, x + k * 0.17, ey - 0.27, az - 0.228);
    }
  }
  strut(g, plastic, V(cx - hw + 0.08, top, tz), V(cx + hw - 0.08, top, tz), 0.07);
  box(g, ceil, spec.cabW - 0.16, 0.04, tz - ez + 1.6, cx, top + 0.05, (tz + ez - 1.6) / 2);
  if (spec.id !== "mtz") for (const k of [-1, 1]) box(g, plastic, 0.3, 0.02, 0.14, cx + k * 0.33, top - 0.015, tz - 0.1, 0.25);
  // задняя часть
  box(g, soft, spec.cabW, 0.7, 0.1, cx, ey - 0.85, ez - (spec.id === "bus" ? 6 : 1.6));
  // дворники
  if (!big) for (const x of [ex, -ex + 0.15]) strut(g, M.black, V(x - 0.05, dy + 0.0, dz + 0.53), V(x - 0.48, dy + 0.025, dz + 0.55), 0.016);
  // капот
  if (spec.id === "x6" || spec.id === "geely" || spec.id === "lada") {
    const hood = poly([[dz + 0.56, dy - 0.3], [dz + 0.56, dy - 0.06], [dz + 1.3, dy - 0.11], [dz + 1.9, dy - 0.25], [dz + 1.9, dy - 0.4]]);
    extrude(g, paint, hood, spec.cabW + 0.14, 0.1);
    for (const k of [-1, 1]) strut(g, paint, V(k * 0.36, dy - 0.055, dz + 0.6), V(k * 0.3, dy - 0.13, dz + 1.5), 0.05, 0.012);
  }

  // сиденья
  const seatAt = (x: number, z: number, y: number) => {
    box(g, seat, 0.46, 0.13, 0.46, x, y, z);
    box(g, seat, 0.46, 0.66, 0.12, x, y + 0.34, z - 0.28, -0.14);
    box(g, seat, 0.2, 0.17, 0.09, x, y + 0.78, z - 0.34);
    for (const k of [-1, 1]) box(g, seat, 0.07, 0.55, 0.16, x + k * 0.22, y + 0.3, z - 0.24, -0.14);
    box(g, accent, 0.008, 0.48, 0.006, x, y + 0.34, z - 0.215, -0.14);
  };
  const petX = spec.id === "mtz" ? -0.45 : spec.id === "belaz" ? ex - 0.62 : spec.id === "bus" ? -0.35 : -ex;
  const seatY = ey - (big ? 1.1 : 0.78);
  seatAt(petX, ez + (spec.id === "mtz" ? 0.15 : 0.02), seatY);
  if (!big) for (const k of [-1, 1]) seatAt(k * 0.42, ez - 1.05, seatY - 0.04);
  if (spec.id === "bus") {
    for (let i = 0; i < 6; i++) for (const k of [-0.85, -0.35, 0.85]) seatAt(k, ez - 1.4 - i * 0.85, ey - 1.15);
    for (const z of [-0.6, -2.4, -4.2]) { cyl(g, std(0xf2c029, 0.6, 0.3), 0.022, 0.022, 2.1, 0.25, ey - 0.45, ez + z); cyl(g, std(0xf2c029, 0.6, 0.3), 0.018, 0.018, 1.8, 0.25, ey + 0.35, ez + z - 0.9, Math.PI / 2); }
    box(g, plastic, 0.3, 0.2, 0.3, -0.25, dy - 0.1, dz - 0.1);
    box(g, accent, 0.18, 0.005, 0.12, -0.25, dy + 0.005, dz - 0.1);
  }
  // центральный тоннель и селектор
  if (!big) {
    box(g, plastic, 0.24, 0.24, 0.9, 0, ey - 0.83, ez + 0.2);
    box(g, trim, 0.19, 0.006, 0.5, 0, ey - 0.706, ez + 0.2);
    cyl(g, M.black, 0.014, 0.02, 0.1, 0, ey - 0.66, ez + 0.3, -0.2);
    mesh(g, new THREE.SphereGeometry(0.035, 12, 8), spec.id === "lada" ? M.black : M.chrome, 0, ey - 0.6, ez + 0.29);
    for (const z of [0.05, -0.05]) cyl(g, M.black, 0.04, 0.04, 0.02, 0, ey - 0.7, ez + z);
  }
  if (spec.id === "mtz" || spec.id === "belaz")
    for (let i = 0; i < 3; i++) {
      strut(g, M.black, V(ex - 0.38 - i * 0.07, ey - 1.25, ez + 0.25), V(ex - 0.4 - i * 0.09, ey - 0.72, ez + 0.32 - i * 0.06), 0.022);
      mesh(g, new THREE.SphereGeometry(0.03, 8, 6), i ? M.black : std(0xc0261c), ex - 0.4 - i * 0.09, ey - 0.7, ez + 0.32 - i * 0.06);
    }
  if (spec.id === "belaz") for (let i = 0; i < 16; i++) box(g, i % 5 === 0 ? accent : M.black, 0.035, 0.025, 0.012, ex - 0.45 - (i % 8) * 0.05, dy - 0.19 - Math.floor(i / 8) * 0.06, dz - 0.015);

  // руль
  const column = new THREE.Group();
  const swz = ez + (big ? 0.46 : 0.5);
  column.position.set(ex, ey - (big ? 0.55 : 0.4), swz);
  column.rotation.x = spec.id === "bus" || spec.id === "belaz" ? 0.85 : 0.32;
  const wheel = new THREE.Group();
  const R = spec.swR;
  const rimMat = std(spec.id === "geely" ? 0x2a2a2c : 0x101012, 0.1, 0.55);
  mesh(wheel, new THREE.TorusGeometry(R, spec.id === "mtz" ? 0.014 : 0.019, 10, 40), rimMat);
  const spokes = spec.id === "mtz" ? [0, 2.1, -2.1] : spec.id === "bus" || spec.id === "belaz" ? [1.57, -1.57] : spec.id === "geely" ? [1.75, -1.75] : [1.7, -1.7, Math.PI];
  for (const a of spokes) box(wheel, rimMat, 0.036, R, 0.015, Math.sin(a) * R * 0.5, Math.cos(a) * R * 0.5, 0.008, 0, 0, -a);
  cyl(wheel, rimMat, R * 0.3, R * 0.33, 0.035, 0, 0, 0.005, Math.PI / 2, 0, 0, 24);
  if (spec.id === "x6") {
    mesh(wheel, new THREE.CircleGeometry(0.026, 24), M.white, 0, 0, -0.015, 0, Math.PI);
    for (const k of [0, Math.PI]) mesh(wheel, new THREE.CircleGeometry(0.022, 12, k, Math.PI / 2), new THREE.MeshBasicMaterial({ color: 0x1a6fd0 }), 0, 0, -0.0155, 0, Math.PI);
    ["#2a9df4", "#1c3f94", "#e0262c"].forEach((c, i) => box(wheel, new THREE.MeshBasicMaterial({ color: c }), 0.007, 0.022, 0.004, 0.012 - i * 0.012, R - 0.006, -0.018));
  } else {
    const logo = canvasTex(128, 48, (c) => { c.fillStyle = "#e8eaee"; c.font = "bold 30px sans-serif"; c.textAlign = "center"; c.fillText(look.brand, 64, 34, 120); });
    mesh(wheel, new THREE.PlaneGeometry(0.075, 0.028), new THREE.MeshBasicMaterial({ map: logo, transparent: true }), 0, 0, -0.018, 0, Math.PI);
  }
  // кисти рук на ободе
  const hands: THREE.Group[] = [];
  for (const k of [1, -1]) {
    const hand = new THREE.Group();
    const a = k * 1.25;
    hand.position.set(Math.sin(a) * R, Math.cos(a) * R, -0.012);
    hand.rotation.z = -a;
    mesh(hand, new THREE.CapsuleGeometry(0.028, 0.045, 4, 10), skin, 0, 0, -0.02).scale.set(1, 1, 0.7);
    for (let f = 0; f < 4; f++) mesh(hand, new THREE.TorusGeometry(0.026, 0.0095, 6, 10, Math.PI * 1.35), skin, 0, -0.033 + f * 0.022, 0.002, -Math.PI / 2, 0, 0).rotation.set(Math.PI / 2, 0, -0.6);
    strut(hand, skin, V(0, -0.01, -0.03), V(-k * 0.02, 0.045, -0.005), 0.018);
    wheel.add(hand);
    hands.push(hand);
  }
  column.add(wheel);
  strut(column, plastic, V(0, 0, 0.02), V(0, 0, 0.2), 0.07);
  g.add(column);
  // предплечья
  const arms = [1, -1].map((k) => {
    const arm = new THREE.Group();
    mesh(arm, new THREE.CylinderGeometry(0.03, 0.052, 1, 10), sleeve, 0, 0, 0);
    mesh(arm, new THREE.CylinderGeometry(0.033, 0.033, 0.09, 10), std(0xe8e8e8), 0, 0.46, 0);
    g.add(arm);
    return { arm, k, shoulder: V(ex + k * 0.27, ey - 0.62, ez - 0.02) };
  });

  // приборы
  const cv = document.createElement("canvas");
  cv.width = 512; cv.height = 192;
  const ctx = cv.getContext("2d")!;
  const clTex = new THREE.CanvasTexture(cv);
  clTex.colorSpace = THREE.SRGBColorSpace;
  const clW = spec.id === "mtz" ? 0.36 : 0.37;
  const clY = dy + (spec.id === "mtz" ? 0.0 : 0.005);
  mesh(g, new THREE.PlaneGeometry(clW, clW * 0.375), new THREE.MeshBasicMaterial({ map: clTex }), ex, clY, dz - 0.035, -0.12, Math.PI, 0).rotation.order = "YXZ";
  box(g, plastic, clW + 0.03, clW * 0.4, 0.03, ex, clY, dz - 0.012);

  const navTex = new THREE.CanvasTexture(nav);
  navTex.colorSpace = THREE.SRGBColorSpace;
  const screenMat = new THREE.MeshBasicMaterial({ map: navTex });
  if (spec.id !== "mtz") {
    const sw = spec.id === "x6" ? 0.34 : spec.id === "geely" ? 0.3 : 0.2;
    const sx = spec.id === "bus" ? ex - 0.52 : ex - 0.4 - sw / 4, sy = dy - (spec.id === "lada" ? 0.14 : 0.015);
    box(g, M.black, sw + 0.02, sw * 0.62 + 0.02, 0.025, sx, sy, dz - 0.03);
    mesh(g, new THREE.PlaneGeometry(sw, sw * 0.62), screenMat, sx, sy, dz - 0.045, 0, Math.PI, 0);
    if (spec.id === "geely") { box(g, M.black, 0.22, 0.12, 0.02, sx - 0.3, sy, dz - 0.03); mesh(g, new THREE.PlaneGeometry(0.2, 0.1), screenMat, sx - 0.3, sy, dz - 0.043, 0, Math.PI, 0); }
    // климат-блок
    for (let i = -1; i <= 1; i++) cyl(g, trim, 0.022, 0.022, 0.025, sx + i * 0.07, dy - (spec.id === "lada" ? 0.27 : 0.19), dz - 0.02, Math.PI / 2);
  }
  // телефон в держателе
  const phone = new THREE.Group();
  phone.position.set(ex + (spec.id === "mtz" ? -0.3 : 0.29), dy + 0.05, dz - 0.09);
  phone.rotation.y = ex > 0 || spec.id === "mtz" ? 0.3 : -0.3;
  box(phone, M.black, 0.085, 0.165, 0.012, 0, 0, 0);
  const phoneTex = navTex.clone();
  phoneTex.repeat.set(0.4, 1); phoneTex.offset.set(0.3, 0);
  mesh(phone, new THREE.PlaneGeometry(0.076, 0.15), new THREE.MeshBasicMaterial({ map: phoneTex }), 0, 0, -0.0075, 0, Math.PI, 0);
  strut(phone, M.black, V(0, -0.08, 0.01), V(0, -0.14, 0.05), 0.014);
  g.add(phone);
  // зеркало заднего вида и ёлочка
  const my = top - 0.1;
  box(g, M.black, 0.23, 0.075, 0.035, cx === 0 ? 0 : cx - 0.3, my, tz + 0.08);
  box(g, std(0x7f98b0, 1, 0.05), 0.2, 0.052, 0.006, cx === 0 ? 0 : cx - 0.3, my, tz + 0.058);
  const charm = new THREE.Group();
  charm.position.set(cx === 0 ? 0 : cx - 0.3, my - 0.035, tz + 0.08);
  cyl(charm, M.white, 0.0015, 0.0015, 0.09, 0, -0.045, 0);
  for (let i = 0; i < 3; i++) mesh(charm, new THREE.ConeGeometry(0.028 - i * 0.006, 0.032, 4), std(0x1f7a3a), 0, -0.14 + i * 0.022, 0);
  g.add(charm);

  const dog = samoyed();
  dog.position.set(petX, seatY + 0.07, ez + (spec.id === "mtz" ? 0.15 : 0.04));
  if (spec.id !== "x6" && spec.id !== "geely") dog.scale.setScalar(0.92);
  g.add(dog);
  g.traverse((o) => (o.castShadow = false));

  const gauge = (x: number, val: number, max: number, label: string, step: number) => {
    ctx.beginPath(); ctx.arc(x, 100, 80, 0, Math.PI * 2); ctx.fillStyle = "#0b0c0f"; ctx.fill(); ctx.lineWidth = 5; ctx.strokeStyle = "#9aa0a8"; ctx.stroke();
    ctx.font = "bold 15px sans-serif"; ctx.textAlign = "center"; ctx.fillStyle = "#fff";
    for (let v = 0; v <= max; v += step) {
      const a = Math.PI * 0.75 + (v / max) * Math.PI * 1.5;
      ctx.fillText(String(v), x + Math.cos(a) * 58, 105 + Math.sin(a) * 58);
      ctx.fillRect(x + Math.cos(a) * 72 - 2, 100 + Math.sin(a) * 72 - 2, 4, 4);
    }
    ctx.fillStyle = "#aaa"; ctx.fillText(label, x, 148);
    const a = Math.PI * 0.75 + Math.min(1, val / max) * Math.PI * 1.5;
    ctx.strokeStyle = "#ff3a20"; ctx.lineWidth = 6; ctx.beginPath(); ctx.moveTo(x, 100); ctx.lineTo(x + Math.cos(a) * 68, 100 + Math.sin(a) * 68); ctx.stroke();
  };
  let last = 0;
  const hp = V(0, 0, 0);
  const update = (d: Dash) => {
    const turn = -d.steer * (big ? 4 : 2.6);
    wheel.rotation.z = -Math.max(-1.5, Math.min(1.5, turn));
    column.updateMatrixWorld(true);
    arms.forEach(({ arm, shoulder }, i) => {
      hands[i].getWorldPosition(hp);
      g.worldToLocal(hp);
      arm.position.copy(shoulder).add(hp).multiplyScalar(0.5);
      arm.scale.y = shoulder.distanceTo(hp) - 0.03;
      arm.quaternion.setFromUnitVectors(V(0, 1, 0), hp.sub(shoulder).normalize());
    });
    charm.rotation.z = d.steer * 0.8 + Math.sin(d.t * 3.1) * 0.05 * Math.min(1, d.speed / 30);
    const head = dog.userData.head as THREE.Group;
    head.rotation.y = Math.sin(d.t * 0.45) * 0.14 * (petX < ex ? 1 : -1);
    head.position.y = Math.sin(d.t * 6) * 0.004;
    if (d.t - last < 0.07) return;
    last = d.t;
    ctx.fillStyle = "#07090d"; ctx.fillRect(0, 0, 512, 192);
    if (spec.analog) {
      const max = spec.vmax > 40 ? 220 : spec.vmax > 18 ? 120 : 60;
      gauge(100, d.speed, max, "км/ч", max / (max > 100 ? 4 : 6));
      gauge(412, d.rpm / 1000, spec.gears > 5 || spec.id === "lada" ? 7 : 3, "x1000", 1);
      ctx.fillStyle = "#" + look.accent.toString(16).padStart(6, "0"); ctx.font = "bold 34px sans-serif"; ctx.textAlign = "center";
      ctx.fillText(d.gear, 256, 70); ctx.font = "bold 26px monospace"; ctx.fillText(String(Math.round(d.speed)).padStart(3, " "), 256, 125);
      ctx.fillStyle = "#3a8"; ctx.fillRect(220, 150, 72 * 0.7, 10); ctx.strokeStyle = "#789"; ctx.lineWidth = 2; ctx.strokeRect(220, 150, 72, 10);
    } else {
      const col = "#" + look.accent.toString(16).padStart(6, "0");
      ctx.strokeStyle = "#232a36"; ctx.lineWidth = 14;
      for (const [x, v] of [[96, d.speed / 260], [416, d.rpm / 7000]] as const) {
        ctx.strokeStyle = "#232a36"; ctx.beginPath(); ctx.arc(x, 100, 72, Math.PI * 0.75, Math.PI * 2.25); ctx.stroke();
        ctx.strokeStyle = x < 200 ? col : "#ff5040"; ctx.beginPath(); ctx.arc(x, 100, 72, Math.PI * 0.75, Math.PI * (0.75 + 1.5 * Math.min(1, v))); ctx.stroke();
      }
      ctx.fillStyle = "#fff"; ctx.textAlign = "center"; ctx.font = "bold 80px sans-serif"; ctx.fillText(String(Math.round(d.speed)), 256, 112);
      ctx.font = "20px sans-serif"; ctx.fillStyle = "#9ab"; ctx.fillText("км/ч", 256, 142); ctx.font = "bold 34px sans-serif"; ctx.fillStyle = col;
      ctx.fillText(d.gear, 96, 112); ctx.fillText((d.rpm / 1000).toFixed(1), 416, 112); ctx.font = "17px sans-serif"; ctx.fillStyle = "#cde"; ctx.fillText("−8 °C   Екатеринбург", 256, 34);
    }
    clTex.needsUpdate = true;
    navTex.needsUpdate = true;
    phoneTex.needsUpdate = true;
  };
  return { group: g, update };
}
