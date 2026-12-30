import * as THREE from "three";
import { canvasTex, rng } from "./util";

export const PANEL = 0, BRICK = 1, STALIN = 2, GLASS = 3, MALL = 4, HOUSE = 5, INDUSTRY = 6, PUBLIC = 7, CHURCH = 8,
  TOWER = 9, GARAGE = 10, KIOSK = 11, OLD = 12, G_SHOP = 13, G_HOME = 14, G_PLAIN = 15;
const LAYERS = 16, S = 256, B = S / 4;

function facade(style: number, day: CanvasRenderingContext2D, night: CanvasRenderingContext2D) {
  const r = rng(style * 977 + 13);
  const rect = (c: CanvasRenderingContext2D, x: number, y: number, w: number, h: number, f: string) => { c.fillStyle = f; c.fillRect(x, y, w, h); };
  const base = ["#d9d7d2", "#d8d4cf", "#e6e0d2", "#8fa9bd", "#d5d5d5", "#cdb9a0", "#c3c6c8", "#e4ded0", "#f2efe8", "#7f97ad", "#b9b6b0", "#d8d8d8", "#e2d8c8", "#b8b8b8", "#c9c6c0", "#c4c1bb"][style];
  rect(day, 0, 0, S, S, base);
  rect(night, 0, 0, S, S, "#000");
  for (let i = 0; i < 1400; i++) rect(day, r() * S, r() * S, 2, 2, `rgba(${r() > 0.5 ? "0,0,0" : "255,255,255"},0.07)`);
  if (style === BRICK || style === OLD)
    for (let y = 0; y < S; y += 6) { rect(day, 0, y, S, 1, "rgba(80,40,20,0.22)"); for (let x = (y / 6) % 2 ? 0 : 7; x < S; x += 14) rect(day, x, y, 1, 6, "rgba(80,40,20,0.18)"); }
  if (style === GARAGE) { for (let x = 0; x < S; x += 16) rect(day, x, 0, 2, S, "#8d8a84"); for (let i = 0; i < 4; i++) rect(day, i * B + 8, S - 46, 46, 44, ["#6b4a35", "#4c5a66", "#7a7a72"][i % 3]); return; }
  const lit = (x: number, y: number, w: number, h: number, p: number) => {
    if (r() > p) return;
    rect(night, x, y, w, h, ["#ffd58a", "#ffc46b", "#fff0c8", "#dcebff", "#ffb35c", "#c7a0ff"][Math.floor(r() * (r() > 0.93 ? 6 : 5))]);
    rect(night, x + w / 2 - 1, y, 2, h, "#000");
  };
  for (let fy = 0; fy < 4; fy++)
    for (let fx = 0; fx < 4; fx++) {
      const x = fx * B, y = fy * B;
      let wx = x + 16, wy = y + 14, ww = 32, wh = 34, p = 0.38;
      if (style === GLASS || style === TOWER) { wx = x + 2; wy = y + 3; ww = 60; wh = 54; p = 0.22; }
      else if (style === MALL) { if (fy % 2) continue; wx = x + 4; wy = y + 24; ww = 56; wh = 22; p = 0.5; }
      else if (style === INDUSTRY) { if (fx % 2) continue; wx = x + 8; wy = y + 12; ww = 90; wh = 22; p = 0.12; }
      else if (style === STALIN || style === PUBLIC || style === OLD) { wx = x + 19; wy = y + 10; ww = 26; wh = 42; }
      else if (style === CHURCH) { if (fx % 2 || fy % 2) continue; wx = x + 22; wy = y + 18; ww = 20; wh = 58; p = 0.4; }
      else if (style === G_SHOP) { wx = x + 4; wy = y + 10; ww = 56; wh = 50; p = 0.95; }
      else if (style === G_HOME) { wx = x + 18; wy = y + 14; ww = 28; wh = 30; p = 0.4; }
      else if (style === G_PLAIN) { if (fx % 2) continue; p = 0.2; }
      if (style === PANEL) { rect(day, x, y, B, 2, "#8e8b86"); rect(day, x, y, 2, B, "#8e8b86"); }
      if (style === STALIN || style === OLD || style === PUBLIC) { rect(day, wx - 5, wy - 7, ww + 10, 5, "#f4efe4"); rect(day, wx - 3, wy + wh, ww + 6, 4, "#f4efe4"); }
      rect(day, wx - 2, wy - 2, ww + 4, wh + 4, style === GLASS || style === TOWER ? "#5d6f80" : "#f1f1ee");
      const g = day.createLinearGradient(wx, wy, wx + ww, wy + wh);
      g.addColorStop(0, style === CHURCH ? "#2b2b33" : "#54708a"); g.addColorStop(0.5, "#26343f"); g.addColorStop(1, "#3d5266");
      day.fillStyle = g;
      if (style === CHURCH || style === OLD) { day.beginPath(); day.arc(wx + ww / 2, wy + ww / 2, ww / 2, Math.PI, 0); day.lineTo(wx + ww, wy + wh); day.lineTo(wx, wy + wh); day.fill(); }
      else day.fillRect(wx, wy, ww, wh);
      rect(day, wx + ww / 2 - 1, wy, 2, wh, "rgba(240,240,240,0.75)");
      if (style !== GLASS && style !== TOWER) { rect(day, wx, wy + wh * 0.3, ww, 2, "rgba(240,240,240,0.6)"); rect(day, wx - 3, wy + wh + 2, ww + 6, 3, "rgba(255,255,255,0.9)"); }
      lit(wx, wy, ww, wh, p);

    }
}

export function facadeArrays() {
  const day = new Uint8Array(S * S * 4 * LAYERS), night = new Uint8Array(S * S * 4 * LAYERS);
  const a = document.createElement("canvas"), b = document.createElement("canvas");
  a.width = a.height = b.width = b.height = S;
  const ca = a.getContext("2d", { willReadFrequently: true })!, cb = b.getContext("2d", { willReadFrequently: true })!;
  for (let i = 0; i < LAYERS; i++) {
    // переворачиваем по Y, чтобы v рос вверх
    for (const c of [ca, cb]) c.setTransform(1, 0, 0, -1, 0, S);
    facade(i, ca, cb);
    day.set(ca.getImageData(0, 0, S, S).data, i * S * S * 4);
    night.set(cb.getImageData(0, 0, S, S).data, i * S * S * 4);
  }
  const make = (d: Uint8Array) => {
    const t = new THREE.DataArrayTexture(d as Uint8Array<ArrayBuffer>, S, S, LAYERS);
    t.format = THREE.RGBAFormat;
    t.colorSpace = THREE.SRGBColorSpace;
    t.wrapS = t.wrapT = THREE.RepeatWrapping;
    t.magFilter = THREE.LinearFilter;
    t.minFilter = THREE.LinearMipmapLinearFilter;
    t.generateMipmaps = true;
    t.anisotropy = 4;
    t.needsUpdate = true;
    return t;
  };
  return { day: make(day), night: make(night) };
}

export function facadeMaterial(night: { value: number }) {
  const t = facadeArrays();
  const m = new THREE.MeshLambertMaterial({ vertexColors: true });
  m.onBeforeCompile = (sh) => {
    sh.uniforms.facDay = { value: t.day };
    sh.uniforms.facNight = { value: t.night };
    sh.uniforms.nightK = night;
    sh.vertexShader = "attribute float layer;\nvarying vec3 vFac;\n" + sh.vertexShader.replace("#include <begin_vertex>", "#include <begin_vertex>\nvFac = vec3(uv, layer);");
    sh.fragmentShader = "uniform highp sampler2DArray facDay;\nuniform highp sampler2DArray facNight;\nuniform float nightK;\nvarying vec3 vFac;\n" +
      sh.fragmentShader
        .replace("#include <map_fragment>", "vec3 fc = vec3(vFac.xy, floor(vFac.z + 0.5));\ndiffuseColor.rgb *= texture(facDay, fc).rgb;")
        .replace("#include <emissivemap_fragment>", "totalEmissiveRadiance += texture(facNight, fc).rgb * nightK;");
  };
  return m;
}

function noiseTex(base: number[], amp: number, size = 256, seed = 5) {
  return canvasTex(size, size, (c) => {
    const im = c.createImageData(size, size), r = rng(seed);
    for (let i = 0; i < size * size; i++) {
      const n = (r() - 0.5) * amp + Math.sin((i % size) / size * Math.PI * 4) * Math.sin(Math.floor(i / size) / size * Math.PI * 6) * amp * 0.12;
      im.data.set([base[0] + n, base[1] + n, base[2] + n, 255], i * 4);
    }
    c.putImageData(im, 0, 0);
  }, true);
}
export const asphaltTex = () => noiseTex([200, 200, 205], 90);
export const groundTex = () => noiseTex([238, 240, 244], 34, 256, 9);

export function glowTex(color = "255,200,120") {
  return canvasTex(64, 64, (c) => {
    const g = c.createRadialGradient(32, 32, 0, 32, 32, 32);
    g.addColorStop(0, `rgba(${color},1)`); g.addColorStop(0.4, `rgba(${color},0.45)`); g.addColorStop(1, `rgba(${color},0)`);
    c.fillStyle = g; c.fillRect(0, 0, 64, 64);
  });
}

export function sparkTex() {
  return canvasTex(64, 64, (c) => {
    const g = c.createRadialGradient(32, 32, 0, 32, 32, 32);
    g.addColorStop(0, "rgba(255,255,255,1)"); g.addColorStop(0.42, "rgba(255,255,255,1)"); g.addColorStop(0.6, "rgba(255,255,255,0.35)"); g.addColorStop(1, "rgba(255,255,255,0)");
    c.fillStyle = g; c.fillRect(0, 0, 64, 64);
  });
}

/** Атлас вывесок: до 64 табличек на одной текстуре (один вызов отрисовки на плитку). */
export class SignAtlas {
  cv = document.createElement("canvas");
  private c: CanvasRenderingContext2D;
  private slots = new Map<string, number[][]>();
  private i = 0;
  constructor() {
    this.cv.width = 1024; this.cv.height = 2048;
    this.c = this.cv.getContext("2d")!;
  }
  uv(text: string, bg: string, fg: string): number[][] | null {
    const key = text + bg;
    const hit = this.slots.get(key);
    if (hit) return hit;
    if (this.i >= 64) return null;
    const col = this.i % 2, row = Math.floor(this.i / 2);
    this.i++;
    const x = col * 512, y = row * 64, c = this.c;
    c.fillStyle = bg; c.fillRect(x, y, 512, 64);
    c.strokeStyle = fg; c.lineWidth = 3; c.strokeRect(x + 5, y + 5, 502, 54);
    c.fillStyle = fg; c.textAlign = "center"; c.textBaseline = "middle";
    let size = 40;
    do { c.font = `bold ${size}px Arial, sans-serif`; size -= 2; } while (c.measureText(text).width > 484 && size > 14);
    c.fillText(text, x + 256, y + 34);
    const u0 = (x + 1) / 1024, u1 = (x + 511) / 1024, v1 = 1 - (y + 1) / 2048, v0 = 1 - (y + 63) / 2048;
    const uv = [[u0, v0], [u1, v0], [u1, v1], [u0, v1]];
    this.slots.set(key, uv);
    return uv;
  }
  get used() { return this.i > 0; }
}
